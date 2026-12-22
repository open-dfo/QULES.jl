"""
    build_start_p_alpha_beta(S, δ, n, tol)

Start from the zero step with scalar curvatures `α ≡ A`, `β ≡ B` that satisfy
every sampled constraint there: `B` is the smallest feasible upper curvature
and `A` the largest feasible lower curvature, each relaxed by a constant factor.
If no such pair exists, start from `α = 0`, `β = tol`, which may be infeasible.
"""
function build_start_p_alpha_beta(S, δ, n, tol)
    B = tol
    for i in eachindex(S)
        half_norm2 = 0.5 * dot(S[i], S[i])
        if half_norm2 > 0.0
            B = max(B, δ[i] / half_norm2)
        elseif δ[i] > 0.0
            return zeros(n), zeros(n), fill(tol, n)
        end
        δ[i] < 0.0 && return zeros(n), zeros(n), fill(tol, n)
    end
    isfinite(B) || return zeros(n), zeros(n), fill(tol, n)

    A = B
    for i in eachindex(S)
        si = S[i]
        norm2 = sum(si[j]^2 for j in eachindex(si))
        if norm2 > 0.0
            A = min(A, 2.0 * δ[i] / norm2)
        end
    end
    return zeros(n), fill(0.75 * A, n), fill(1.5 * B, n)
end
