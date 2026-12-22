# Pairwise Jacobi frame learning (`rotation = true`) from existing evaluations.
# Recover only the two curvature functionals needed for each rotation:
#
#     uᵢⱼ = 2(QᵀHQ)ᵢⱼ,
#     vᵢⱼ = (QᵀHQ)ᵢᵢ - (QᵀHQ)ⱼⱼ.
#
# Eliminate the gradient with `D*w = 0`; minimum-norm SVD projections seek
#
#     D*Diag(w_off)*Dᵀ  = qᵢqⱼᵀ + qⱼqᵢᵀ,
#     D*Diag(w_diag)*Dᵀ = qᵢqᵢᵀ - qⱼqⱼᵀ,
#
# for columns `qᵢ`, `qⱼ` of `Q`, using the projection even if a target is not
# exactly representable. Set `θᵢⱼ = 0.5*atan(uᵢⱼ, vᵢⱼ)`. No objective
# evaluations are added; the envelope curvatures are not used.

"""
    build_givens(n, i, j, theta)

Return the n×n Givens rotation by `theta` in the `(i, j)` plane.
"""
function build_givens(n::Int, i::Int, j::Int, theta::Float64)
    G = Matrix{Float64}(I, n, n)
    c = cos(theta)
    s = sin(theta)
    G[i, i] = c
    G[i, j] = -s
    G[j, i] = s
    G[j, j] = c
    return G
end

"""
    svec_sym(X)

Frobenius-isometric vectorization of a symmetric matrix. Diagonal entries are
stored unchanged and upper-triangular off-diagonal entries are scaled by `sqrt(2)`.
"""
function svec_sym(X::AbstractMatrix{Float64})
    n = size(X, 1)
    v = Vector{Float64}(undef, div(n * (n + 1), 2))
    idx = 0
    for i in 1:n
        idx += 1
        v[idx] = X[i, i]
        for j in (i + 1):n
            idx += 1
            v[idx] = sqrt(2.0) * X[i, j]
        end
    end
    return v
end

# Only D determines the projection. The targets change after each rotation.
function orientation_projection(D::AbstractMatrix{Float64})
    n, M = size(D)
    dscale = maximum(norm(view(D, :, k)) for k in 1:M; init=0.0)
    iszero(dscale) && return nothing

    Dn = D ./ dscale
    N = nullspace(Dn)
    nullity = size(N, 2)
    nullity == 0 && return nothing

    L = zeros(Float64, div(n * (n + 1), 2), nullity)
    for ell in 1:nullity
        w_ell = view(N, :, ell)
        A_ell = (Dn .* reshape(w_ell, 1, M)) * Dn'
        L[:, ell] = svec_sym(A_ell)
    end

    F = svd(L; full=false)
    sigma_max = isempty(F.S) ? 0.0 : maximum(F.S)
    svd_tol = max(size(L)...) * eps(Float64) * sigma_max
    keep = findall(sigma -> sigma > svd_tol, F.S)
    isempty(keep) && return nothing
    return (; N, dscale, V=F.V[:, keep], U=F.U[:, keep], S=F.S[keep])
end

# Minimum-norm weights with D*w = 0 and quadratic moment projected onto T.
function target_functional_weights(D::AbstractMatrix{Float64},
                                   T::AbstractMatrix{Float64},
                                   projection=orientation_projection(D))
    target = svec_sym(T)
    if projection === nothing || iszero(norm(target))
        return (w=zeros(Float64, size(D, 2)), success=true)
    end
    (; N, dscale, V, U, S) = projection
    z = V * ((U' * target) ./ S)
    w_normalized = N * z

    # Dn*Diag(w_normalized)*Dn' = T implies
    # D*Diag(w)*D' = T for w = w_normalized/dscale^2.
    w = w_normalized ./ dscale^2
    success = all(isfinite, w)

    return (w=w, success=success)
end

"""
    pair_curvature_functionals(Q, D, delta, i, j)

Recover the cross-curvature `u = 2(Q' * H * Q)[i,j]` and diagonal contrast
`v = (Q' * H * Q)[i,i] - (Q' * H * Q)[j,j]` directly from function values.
"""
function pair_curvature_functionals(Q::AbstractMatrix{Float64},
                                    D::AbstractMatrix{Float64},
                                    delta::AbstractVector{Float64},
                                    i::Int,
                                    j::Int,
                                    projection=orientation_projection(D))
    qi = view(Q, :, i)
    qj = view(Q, :, j)
    T_off = qi * qj' + qj * qi'
    T_diag = qi * qi' - qj * qj'

    off = target_functional_weights(D, T_off, projection)
    diag = target_functional_weights(D, T_diag, projection)
    success = off.success && diag.success

    u = success ? 2.0 * dot(off.w, delta) : 0.0
    v = success ? 2.0 * dot(diag.w, delta) : 0.0
    success = success && isfinite(u) && isfinite(v)

    return (u=u, v=v, success=success)
end

"""
    jacobi_pair_update(Q, D, delta, i, j)

Rotate columns `i` and `j` of `Q` by `θ = 0.5*atan(u, v)` from the recovered
pair functionals. Return `Q` unchanged if recovery fails.
"""
function jacobi_pair_update(Q::AbstractMatrix{Float64},
                            D::AbstractMatrix{Float64},
                            delta::AbstractVector{Float64},
                            i::Int,
                            j::Int,
                            projection=orientation_projection(D))
    n = size(Q, 1)

    res = pair_curvature_functionals(Q, D, delta, i, j, projection)
    if !res.success
        return Q
    end

    # atan(0,0) returns 0.0 in Julia.
    theta = 0.5 * atan(res.u, res.v)
    G = build_givens(n, i, j, theta)
    Q_next = Q * G

    return Q_next
end

"""
    jacobi_orientation_sweep(Q, D, delta)

Apply one cyclic Jacobi sweep over the pairs (1,2), (1,3), ..., (n-1,n).
"""
function jacobi_orientation_sweep(Q::AbstractMatrix{Float64},
                                  D::AbstractMatrix{Float64},
                                  delta::AbstractVector{Float64})
    n = size(Q, 1)
    Qwork = copy(Q)
    n < 2 && return Qwork
    projection = orientation_projection(D)

    for i in 1:(n - 1)
        for j in (i + 1):n
            Qwork = jacobi_pair_update(Qwork, D, delta, i, j, projection)
        end
    end

    return Qwork
end

"""
    orientation_update(Q, p, S, delta, delta_plus)

Run one Jacobi sweep on `D = [-p S]` and `δ = [delta_plus; delta]`.
"""
function orientation_update(Q::AbstractMatrix{Float64},
                            p::AbstractVector{Float64},
                            S::AbstractMatrix{Float64},
                            delta::AbstractVector{Float64},
                            delta_plus::Float64)
    d0 = -p
    D = hcat(d0, S)
    del = vcat(delta_plus, delta)

    return jacobi_orientation_sweep(Q, D, del)
end
